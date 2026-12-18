# Enemies: a larger goblin chief, a mana delay, and a roving gang of smugglers

[[../../../00 Docs Map|Docs map]] · [[../README|docs index]] · [[../ROADMAP|roadmap]] · [[characters|characters]] · [[fight|fight]] · [[magic|magic]] · [[puzzles|puzzles]] · [[traps|traps]] · [[land|land]] · [[open-world|open world]] · [[fog|fog]]

| | |
|---|---|
| Status | Designed 2026-12-10. `[foe-1]` built 2026-12-10 (branch `feature/foe-balance`), reviewed by an assistant, not by the owner (owner check 71). `[foe-2]` and `[foe-3]` built 2026-12-11 (branch `feature/foe-gang`), not reviewed by the owner (owner check 74); "`[foe-2]` and `[foe-3]` as built" says what of them is left for later. `[foe-4]` built 2026-12-16 (branch `feature/foe-roving`), not reviewed by the owner (owner check 88). `[foe-5]` built 2026-12-16 on the same branch, not reviewed by the owner (owner check 88). `[foe-6]`: designed, not built. |
| Decided | - The owner, 2026-12-10, verbatim: "plan increase size of goblin chief and x3 healts amout, and add new kind of enemies is routing gang of thieves/smugglers, with different attack set and most of them is AOE like at goblin chief. BTW now 0.5 sec to kill chief, just spam fireballs, they too cheap and we need mana regen delay after use".<br>- Us (this design): the first stage is a balance fix of one slot (`[foe-1]`): the chief 1.5x larger with 3x health, goblins take each spell's own damage, a mana regeneration delay with a ramp, the Fireball at 10 mana. The gang reuses the goblins' brain, budgets and wire, and hurts only through `DealDamage`. |
| Next | The owner's checks 71, 74, 88 and 95; then `[foe-6]` (tuning). |
| Open | "Open questions" 1-11, each with the recommended answer. |
| History | - |
| Marks | **(m)** measured, **(c)** computed, **(e)** estimate. Code read at engine `81b2fb1` (`sim::GoblinRules`, `sim::SpellTable`, `Server::Impl::GoblinSpell`); the overcharge from `feature/overcharge` (slot3, magic.md "The overcharge (decided 2026-12-09)"). |

Related: [characters.md](characters.md) ("Goblins", the chief's slam and charge, "Goblins in sim zones"),
[fight.md](fight.md) ("Damage": `DealDamage`), [magic.md](magic.md) ("Casting: mana, gestures and projectiles",
"Charged casts", "The Fireball and LMB, the hands", "Readability rules"), [puzzles.md](puzzles.md) ("Quests and
progress": the reward rules), [traps.md](traps.md) (`DamageCause::Trap`), [land.md](land.md) (roads, the village),
[open-world.md](open-world.md) (sim zones, idle regeneration), [fog.md](fog.md) (puffs: the smoke bomb).

## The numbers today (read in the code)

| Value | Where | Today |
|---|---|---|
| Chief health / a goblin's | `sim::GoblinRules::chiefHealth`, `health` | 120 / 50 |
| Collider and hit volume (every goblin, the chief too) | `GoblinRules::height`, `radius` | 1.1 m, 0.35 m |
| Chief swing, slam, charge | `chiefHit`, `slamDamage` / `slamRimDamage`, `chargeDamage` | 15 every 42 ticks; 24 to 8 within 3.5 m, every 300 ticks; 20, every 420 ticks |
| A spell's damage to goblins | `Server::Impl::GoblinSpell` (`kSpellGoblinDamage` 25, `kSpellGoblinRadius` 2.5 m); offline `GoblinCrowd::OfflineSpell` the same | **a flat 25 at the hit point, 0 at 2.5 m, for every spell**; a bore's stopped goblin takes its `directDamage` as well; Burning never reaches goblins |
| Mana | `SpellTable::manaPool`, `manaPerTick` (1/60 units) | 100 mana; +15 a second from the tick of the last cast, no delay |
| Gap between spells | `spellGapTicks` | 12 ticks: at most 5 casts a second |
| Fireball | `SpellTable::fireball` | 5 mana, splash 20 within 1 m, Burning 1 s, 50 m/s |
| Overcharge (slot3, about to merge) | `SpellTable::overchargePermille` | a 2 s hold casts the Fireball, Shatter Spike, Rebar Lance, Punch, Pitchfall, Rune Trap or Meteor Leap at x 1.5 for the same mana |

A Fireball that an enemy stops lands on the chief's capsule, about 0.4 m from the point `GoblinsNear` measures from
(feet + 0.55 m), so it deals 25 x (1 - 0.4 / 2.5) = **21** (c).

## Time to kill the chief: now and after `[foe-1]`

One player, standing in reach, no misses, from a full pool, the gap of 12 ticks, flight time left out. "After" is
`[foe-1]`'s rules below: 360 health, each spell's own damage, a regeneration delay of 60 ticks and a ramp of 60
ticks, the Fireball at 10 mana (since replaced by its charge curve: "Measured" below). All values (c) from the table values; the `--chief-ttk` script measures them.

| Spell (tap) | Now: damage per cast, casts, time | After: damage per cast | After: time, one spell spammed |
|---|---|---|---|
| Fireball | 21; 6 casts; **1.0 s** (two players 0.4-0.5 s: the owner's report) | 20 + Burning 8 a second | 10 casts from the pool in 1.8 s (222 with the burn), then one cast every 2.17 s from an empty pool: **12.6 s** |
| Shatter Spike | 45 + 21 = 66; 2 casts; **0.2 s** | 45 | 6 casts in 1.0 s (270, 10 mana left), then one after 1.8 s and one after 2.5 s: **5.3 s** |
| Rebar Lance | 66; 2 casts; **0.2 s** | 45 and Root | **5.3 s** |
| Punch (4 m) | 21; 6 casts; 1.0 s | 45 | **5.3 s**, inside the slam's reach |
| Pitchfall | 21; 6 casts; 1.0 s + 3.3 s of regen = **4.3 s** | 45 | 4 casts (180) in 0.6 s, then one every 3.17 s: **13.3 s** |
| Overcharged Fireball (2 s hold; after the slot3 merge) | 21 (flat); 6 holds; 12 s | 30 + Burning | a hold-bound 2.0 s each: 38 per 2 s, **19 s** |
| Good play (below) | - | - | **about 5.3 s of casting, 6-8 s with the dodges** |

**Good play after `[foe-1]` (c):** the 15-mana spells give 3 damage a mana, the Fireball 2 plus its burn. Open with the
pool: Rebar Lance (its Root holds the chief out of its charge), Shatter Spike, Punch after a slam lands, three more of
them: 6 casts, 270 in 1.0 s. Then two overcharged Shatter Spikes (67.5 each), each held 2.0-2.3 s while the
regeneration runs during the hold: 405 by 5.3 s. The chief's slam (every 5 s) and charge (every 7 s) cost 1-2 s of
dodging. Fewer casts, more damage a mana, and the overcharge, beat Fireball spam by more than 2x.

**Targets** (accepted by `[foe-1]`'s script, within 15 %): one spell spammed by one player **10 s or more** for the
Fireball, 5 s or more for any 15-mana spell; good play by one player **6-8 s** with the dodges; a party of 4 with party scaling
(`[foe-2]`, open question 3) **4-6 s**. A goblin of 50 health still dies to 3 Fireballs (0.4 s) or one Shatter Spike
and a Fireball: the small goblins stay fodder.

**Measured (m, `--chief-ttk`, gate G32, 2026-12-10, with the Fireball's charge curve):** one player, no misses, from a
full pool, the server's gap, mana delay and zone cap; the pilot's aim walks over 8 points of the chief's capsule.

| Row | Time | Casts | The design's (c) | Note |
|---|---|---|---|---|
| Fireball spam (taps: 4 mana, splash 8) | **23.87 s** | 36 | 12.6 s (the flat 10-mana ball) | 74 of the 360 from Burning; 13.30 s at the flat 10 mana |
| Shatter Spike spam | 5.05 s | 8 | 5.3 s | |
| Rebar Lance spam | 5.73 s | 8 | 5.3 s | target 5.9 s: casts lost to the zone cap |
| Punch spam (3 m) | 6.12 s | 8 | 5.3 s | target 6.1 s: casts lost to the zone cap |
| Pitchfall spam | 13.52 s | 8 | 13.3 s | |
| Charged Fireball (each held 2 s: 12 mana, splash 60) | **8.12 s** | 5 | - | 64 from Burning, 70 mana left; 18.12 s when the overcharge was a flat x 1.5 |
| Good play | **6.55 s** | 8 | 5.3 s | target 6.5 s; 7.5-8.5 s with the dodges |

The (c) times left out the caster's zone cap (`CastContext::maxZonesPerPlayer`, 4 live or pending a player, as on the
server): Shatter Spike, Rebar Lance and the Punch leave zones, and a cast over the cap is refused with its 12-tick gap
spent. So the Lance, the Punch and good play take 0.4-1.2 s more than the table above; their targets in
`sim::ChiefTtkRows` count it, and G32 accepts good play up to 7.5 s (its target plus 15 %). Fireball spam takes 3x the
held Fireballs' time and over 3x the good play's; G32 requires the held Fireballs in 60 % of the taps' time or less.

**The owner's playtest of 2026-12-10** ("fireball spam still best strategy 5 mana so 20 spell in sinle tick kills
everything"): two causes. (1) The server judged the cast gap at each input's own tick, so a burst of late inputs was
captured whole in one server tick; the server now also limits captures in its own ticks (magic.md "The cast rate").
(2) A tap was as strong as a held ball for less time; the Fireball now follows an exponential charge curve (magic.md
"The Fireball's charge curve"): a tap 4 mana and a splash of 8, the full hold 12 mana and 60, 2.5x the damage a mana.

**The gang's members, measured (m, `GangTtk.EveryMemberDiesToOnePlayer`, 2026-12-18; input for `[foe-6]`):** the same pilot,
one member alone and standing, 6 m away. A charged row starts with a full charge: add the 2 s hold before its first ball.

| Member (health) | Fireball taps | Fireball held to full | Shatter Spike |
|---|---|---|---|
| Leader (180) | 3.72 s, 19 casts | 4.12 s, 3 casts | **0.62 s**, 4 casts |
| Potter (60), Trapper (60) | 1.32 s, 7 casts | 1 ball | 0.22 s, 2 casts |
| Lookout (50) | 1.12 s, 6 casts | 1 ball | 0.22 s, 2 casts |
| Powderman (70) | 1.52 s, 8 casts | 1 ball and 1.3 s of burn | 0.22 s, 2 casts |

Two points for the owner's tuning: the leader dies to the Shatter Spike 8x faster than the chief (5.05 s), and against
the leader held Fireballs are slower than taps (the chief's rows show the reverse). The test checks only that each member
dies with no refused cast and that the leader lasts longest; it holds no target time.

## `[foe-1]`: the chief, the damage rule, the mana delay

**The chief, 1.5x larger with 3x health.**
- `GoblinRules` gains `chiefHeight` 1.65 m, `chiefRadius` 0.53 m and `chiefScale` 1.5 (the figure's scale on the
  client, from the record's `kChief` flag: no wire change). Every place that reads `height` / `radius` for a goblin
  reads the chief's pair for the chief: the kinematic step (head room, walls), `RayGoblin`, `GoblinsInBlast`, the
  spell stoppers (`GoblinCrowd::Stoppers`, the server's), `GoblinsNear`'s centre (feet + half the height). A helper
  `sim::GoblinSize(rules, goblin)` keeps it in one place.
- `chiefHealth` 120 -> 360. The blood stages read `maxHealth`, so they follow. `GoblinRecord`'s health and maxHealth
  stay one byte each: the server sends them in units of `ceil(maxHealth / 255)` (2 for the chief, 1 for a goblin of
  50), rounded up, so the bytes and the blood stages' fractions hold with no wire change.
- The slam grows with the body: `slamTrigger` 2.6 -> 3.0 m, `slamRadius` 3.5 -> 4.0 m (damage unchanged: 24 to 8).
  Its push zone follows (`GoblinSlamZone`).
- The mine: the Mother Lode (the chief's hall) is 14 m high and the low drift 3.5 m; a test walks the chief's capsule
  (1.65 x 0.53 m) over the whole hall and up the low drift to the Great Dig, so a chief that chases can follow
  (goblin-mines.md).

**Goblins take each spell's own damage** (the Fight contract: goblins are the server's, damage through `DealDamage`).
- `GoblinSpell` / `OfflineSpell`'s flat 25 goes. Each spell's damage to a goblin is what it deals to a player:
  `directDamage` to a goblin its projectile or bore stops; `splashDamage` with the same fall-off as for players
  (`GoblinsNear` with the spell's splash radius and centre); `zoneDamage` and `scorchDamage` in their shapes; all
  scaled by the charge (`sim::ChargedSpell`, x 1.3, or x 1.5 overcharged). Burning reaches goblins (8 a second for the
  spell's `burnTicks`, one Burning at a time, the strongest wins: magic.md readability rule 7). The server's Cast-button
  blast keeps `GoblinsInBlast` with the fight's blast rule.
- `sim::ResolveCast` already lists player damage as `SpellDamage`; goblin targets join that list (`SpellDamage::goblin`,
  as bores do today), so one path deals both and offline calls the same code.

**The mana regeneration delay** (server only, integers; offline the same code).
- `SpellTable` gains `manaRegenDelayTicks` 60 (1 s) and `manaRampTicks` 60 (1 s). After a cast (and after each stream
  pulse) no mana comes back for the delay; then the rate rises in a straight line from 0 to `manaPerTick` (15, 0.25
  mana a tick) over the ramp; then it stays.
- **Closed form** in `sim::ManaAt` (`caster.manaTick` is already the last cast's tick): with `k = tick - manaTick`,
  `D` the delay, `R` the ramp and `r` the rate, the gain is 0 for `k <= D`; `r * n * (n + 1) / (2 * R)` (integer
  division of the sum) for `n = k - D` up to `R`; then that plus `r * (k - D - R)`. Capped at the pool. No float, no
  per-tick state.
- **The Fireball's charge curve** (replaces "the Fireball costs 10 mana", the owner's playtest of 2026-12-10): a tap
  costs 4 mana and deals a splash of 8 with 3 of Burning; a 2 s hold costs 12 and deals 60 with 24 of Burning, at the
  overcharge's size. Exponential between them (magic.md "The Fireball's charge curve"). A tap from an empty pool comes
  back in 1.73 s, a full hold in 2.3 s.
- **Charged casts and the overcharge stay as they are for the other spells:** the charge comes only from input levels
  and never changes their cost; holding is not casting, so the regeneration runs during a hold. That is what makes the overcharge the efficient
  way to fight (1.5x for the same mana while the pool refills), and spam the wasteful way.
- **The stream** (Molten Pour on RMB): each pulse is a cast, so the pool does not refill while it pours. At the old
  6.5 mana a pulse a full pool ran dry in about 3 s once the refill stopped (the 5.4 s of the plan counted the refill
  that the delay takes away); `[foe-1]` sets `streamMana` to 3.75, so a full pool pours about 5.2 s again (26 pulses).
- **What a player sees:** the HUD's mana bar dims its refill part during the delay and fills from the ramp
  (`DrawVitals`, presentation from the owner block's mana, which the server already sends).
- **Against players (PvP, fight.md):** a player of 100 still falls to 4 Fireballs and their burn (0.6-0.8 s from a
  full pool, unchanged); a sustained duel slows (one Fireball every 2.17 s once dry instead of three a second). Updraft,
  Dash and Meteor Leap cost what they did; the delay is the same for every spell (open question 2).

## `[foe-2]`: the foe framework and party scaling

- **One brain framework, kinds of foe.** `sim::GoblinSet` becomes `sim::FoeSet` with a `FoeKind` (goblin, chief, and the
  gang's roles); `GoblinRules` becomes per-kind data (`sim::FoeDef`: size, health, speeds, sight, the attack list).
  The brain's states (idle, chase, attack, retreat, flee, dead), sight every 10 ticks, the kinematic step and the
  respawn stay one code path. Wire: `GoblinRecord` gains a `kind` byte (`GoblinStates` stays one message), protocol
  bump.
- **Attacks as data.** An attack is `{trigger range, wind-up ticks, recover ticks, cooldown ticks, shape (ring, cone,
  line, thrown), damage centre and rim, status (Root, Chill, Burning, Blind), a zone (Impulse, Shove, Chill) and an
  effect id}`. The chief's slam and charge become two rows; nothing in the brain names them.
- **Thrown attacks:** an event `FoeThrow {foe u16, kind u8, from q, to q, launchTick u32, landTick u32}` (24 B) goes to
  the clients near; they draw the arc and a ring at the landing point for the whole flight. The server deals the damage
  at `landTick`. Integer flight time from the distance (as the Flow's arc), so the ring's time is exact.
- **Party scaling:** the chief's health when it first sees a player is 360 x (1 + 0.75 x (players within 30 m - 1)),
  at most x 3.25 (1170 for 4): recorded once per fight in `maxHealth`, sent as the blood stages are. Open question 3.
- `DamageCause::Gang` = 9 (wire; `Trap` = 8 is traps.md's).

## `[foe-3]` and `[foe-4]`: the roving gang of smugglers

**Who they are.** Smugglers of the Tamberlough edge who carry goods past the Ledgerwards' tallies (the setting's tone;
names are the owner's to change). A gang is 4-6 members of these roles:

| Role | Count | Health | Attack (most are areas) | Telegraph (at least 0.4 s, magic.md rule 2) | Counters by spell |
|---|---|---|---|---|---|
| **Potter** | 1-2 | 60 | lobs a **fire pot**: a 2.5 m ring, 25 at the centre to 8 at the rim, Burning 2 s, pitch on the ground for 3 s (an `IgniteSphere` and a Pitch `MapMask`, integer ops) | a 0.5 s wind-up with the pot raised; the arc and a red ring on the ground for the whole flight (0.6-1.2 s) | Frost on the pitch freezes it (quench); Barricade Wave stops the lob (it lands on the wall); Punch's dispel; Dash out of the ring |
| **Lookout** | 1 | 50 | throws a **smoke bomb**: a fog puff of 4 m (fog.md puffs: centre T >= 0.35) and Blind 2 s inside (the HUD dims, no damage), then runs to a flank | a hiss and a spark for 0.5 s; the throw is short (6 m) | Updraft or Punch clears the puff early (the wind holes of fog.md "Puzzle fog"); Flash Freeze roots the runner; any hit on the bomb in flight makes it burst there |
| **Trapper** | 1 | 60 | throws **caltrops** (a 3 m disc, 5 a step and Chill while inside, for 6 s) or a **net** (Root 1 s within 1.5 m of its landing; the guard rule: then FREE 1.5 s) | caltrops scatter visibly and glint; the net's wind-up 0.6 s with the net spun overhead | Thermal burns the net in flight and the caltrops' sack; Updraft over the disc; Rebar Lance roots the trapper first |
| **Powderman** | 1 | 70 | rolls or sets a **powder keg**: a 3 s fuse, then a blast of radius 4 m, 45 at the centre to 10 (no one-shot: readability rule 6), a terrain carve of power 6 (a server blast through the cast pipeline: integer ops, the load check as any blast) | the fuse burns with sparks and a ticking sound; a ring of 4 m on the ground for the 3 s | Frost douses the fuse (a Cold hit on the keg: no blast); Punch shoves the keg back at the gang; Barricade Wave between; Fireball sets it off early, where it is |
| **Leader** | 1 | 180 (x party scaling as the chief) | a **cleave**: a 120-degree cone of 3 m, 20 and a Shove 8 m/s; a **rally horn** every 20 s: the gang's cooldowns run 1.5x faster for 6 s | the cleave's 0.6 s wind-up with the blade drawn back; the horn's 1 s blow with the horn raised | Rebar Lance's Root holds it out of its cleave; Shatter Spike's Chill slows the horn; kill the leader first: the gang flees (below) |

- **Damage** only through `DealDamage` with `DamageCause::Gang` (`[foe-2]`). The gang hurts players (any team) and
  goblins (two kinds of enemy may fight; a fire pot hits whoever stands in it). Their own areas spare the gang's own
  members (the zone's `spared` rule of open-world.md).
- **The brain.** The goblins' brain with roles' preferred ranges: potters and the trapper keep 8-14 m away and throw;
  the powderman places a keg where players cluster (the densest 4 m circle of seen players) and backs off; the
  lookout smokes the player who targets the leader; the leader closes in. When the leader dies, the others flee
  (`fleeTicks` 300) and drop their goods.
- **Readability.** One attack at a time per member; at most 3 areas on the ground at once per gang (a gang-level
  cap, the oldest wins); every area has a ring for its whole wind-up and life. Colours: fire orange, smoke grey, Chill
  and nets pale blue, the keg's ring red with a ticking mark.

**Roving on the land map (`[foe-4]`).**
- **Where: the forest east of the village and the castle** (the owner, 2026-12-10: "routing gang will route on right
  side from castle and village in forest"). We read "right side" as **east**, the right of the drawn map (north up),
  which is also the right hand of a player on the castle road who looks north up the grassland. On the map
  (`assets/world/world.json`, at the village origin: world = map metres - (2448, 680)): the village is at world (0, 0),
  Hollowkeep's middle at (-145, -148) on the western ridge's spur, and the starter grassland (region 8) runs from x
  -178 to +172. East of it lies **forest region 4** (centre (262, 32), x -283 to +617, z -510 to +595), with the small
  mountain region 9 north of it (z -535 to -165). The gang's band is that forest between the castle's and the
  village's latitudes: **x from +180 to +450, z from -160 to +120** (about 270 x 280 m), its west edge facing the
  grassland between the two. Its nearest point is about 180 m from the village middle and 330 m from the castle's
  middle: outside the village ring and the castle event zone (200 m).
- **Camps.** The land planner places 3-5 **smugglers' camps** in the band (a land structure type, [structures.md](structures.md)
  rules and the foundations rule): a clearing of 14-18 m in the trees (the plant layer leaves it empty, as roads do),
  a lean-to, a fire ring, a cart track, crates. Rules: on ground with slope under 0.3, 60 m or more apart, 25 m or
  more inside the forest's edge, 48 m from any spawn. Two **lookout points** at the forest edge look out over the
  grassland: one toward the village road, one toward the castle road.
- **Routes.** At the land's bake the server and every client plan the same **route set** (a pure function of the map,
  like the structures): forest trails (the trail tool's A\* on the fine grid, with trees as cost and the band as the
  bounds) that join the camps and the two lookouts in one loop of 600-1000 m. A route never leaves the band, never
  comes within 20 m of a road's middle except to cross it, and never reaches the grassland more than 10 m past the
  forest's edge (at the lookouts). The band lies partly outside the starter region's fine grid: its trails then run
  on the coarse grid's 5 m cells, which is enough for a walking gang.
- **A gang between zones.** While no sim zone holds it, a gang is not simulated: its place is a closed function of the
  server tick along its route (walk 1.4 m/s with a cart, camp 180 s at each camp, 60 s at each lookout), so it costs nothing and comes back
  where it should be. When a zone's window meets that place, the zone **materialises** the gang there (members around
  a cart, at their route positions) and steps it with the brain. When it leaves every zone window (or the zone ends),
  the gang goes back to its route clock where it is (the route's nearest point and the time offset are stored: 8 B).
- **One gang in the world at first** (`gangs = 1` session key, `world.session`); a wiped gang re-forms after 600 s at
  the camp of the band farthest from every player.
- **At a camp** the gang sets a campfire (a `torch` light, presentation), a cart and 2-3 crates of goods (the
  loot). The members idle round the fire: a gang at camp is the ambush that a player plans (puzzle-like: Frost the
  powderman's kegs first, Updraft the smoke).
- **Offline** the same code: the offline game has one zone (its window), so the gang appears when its route clock
  passes near the player, and `--gang` places it at a stop in view.

**Loot and rewards** (puzzles.md's reward rules: no combat power).
- **Bounty tallies:** a gang's leader killed gives a tally to every player within 30 m who damaged a member
  (`QuestState`, `[pz-3]`).
- **The smugglers' key:** the leader drops a key flag that opens the gang's **cache** (a `Seal` in a ruin's cellar,
  structures.md "Ruin with a vault") with looks (a cape trim, a staff glyph) and lore notes.
- **Goods:** the crates are bodies that can be carried (LMB) to the village's tally board for a second tally (a
  `Reach` step with the crate in hand): fun, and no power. Crates take piece slots as any body (L9: a lifetime of
  300 s once dropped).

## `[foe-2]` and `[foe-3]` as built (2026-12-11)

Built in one slot, because the owner asked for the gang. What differs from the plan above, and what is left:

- **Kinds, one id space, two sets.** `sim::FoeKind` (Goblin 0, Chief 1, Potter 2, Lookout 3, Trapper 4, Powderman 5,
  Leader 6) is on every `sim::Goblin` and in `GoblinRecord::kind` (23 B). `sim::GoblinSet` was not renamed to `FoeSet`:
  the dungeon's goblins and the gang are two `GoblinSet`s, and `GoblinSet::firstId` keeps their ids apart (the dungeon
  from 1, the gang from 1001), so `DamageEvent::goblin`, the spell stoppers, Burning and the wire name one foe by one
  id (`sim::FindFoe`). `sim::FoeGround` is the goblins' footing, shared with the gang.
- **Attacks as data for the gang only.** `sim::FoeDef` and `sim::FoeAttack` (`sim::GangDef`) hold the five roles; the
  chief's slam and charge stay in `GoblinRules` and the goblins' brain (moving them to rows is left: no gain until a
  second kind needs them).
- **Party scaling** (`sim::PartyScaledHealth`, `sim::ScaleForParty`): the chief's and the leader's health grow once per
  life, at the first sight, by the living players within 30 m: x (4 + 3 (n - 1)) / 4, at most x 3.25. A lone player
  meets the chief of `[foe-1]`.
- **Thrown attacks**: `sim::FoeThrow` (foe, item, from, to, launch tick, land tick, life) goes to the clients within
  80 m of the landing as `FoeThrows` (32; 34 B a throw, not the planned 24: from and to as 1/256 m). The flight is
  0.6-1.2 s (36 + 2.5 ticks a metre, at most 72). The aim locks at the launch, so the ring the client draws for the
  whole flight is where it lands.
- **The roles as built** (`sim::GangDef`; health, range kept, the attack):

  | Role | Health | Keeps | Attack (wind-up, cooldown) |
  |---|---|---|---|
  | Leader | 180 (party scaling) | closes in | cleave: a 120-degree cone of 3 m, 20, and a Shove zone (800 cm/s, lift 300) issued at the wind-up's start (36 ticks, every 2 s); the rally horn (1 s, every 20 s, first 5 s into a fight): cooldowns 2/3 as long for 6 s |
  | Potter (x2) | 60 | 8-14 m | fire pot (30 ticks, 3.5 s): a ring of 2.5 m, 25 to 8 at the landing, then 4 every 0.5 s inside for 3 s |
  | Lookout | 50 | 4-7 m | smoke bomb (30 ticks, 7 s): a cloud of 4 m for 4 s, no damage |
  | Trapper | 60 | 5-9 m | net (36 ticks, 6 s; outside the area cap): a Root zone of 1.5 m for 1 s at the landing; caltrops (30 ticks, 8 s): a disc of 3 m for 6 s, 5 every 0.5 s and a Chill zone (8/16, tail 30 ticks) |
  | Powderman | 70 | 9-15 m | powder keg (36 ticks, 10 s) at the densest 4 m circle of players: a 3 s fuse, then 45 to 10 within 4 m |

- **The brain** (`sim::StepGang`): sight every 10 ticks (24 m); what one member sees the gang knows (`alertTarget`);
  each member keeps its role's range from its target and steps sideways while in it; one wind-up at a time; at most 3
  areas in flight or on the ground per gang (a wind-up reserves its area); a leash of 45 m round the camp. A member
  killed in its wind-up never throws; a leader killed in its wind-up never shoves (the zone is cancelled). When the
  leader falls the others flee for 5 s, then go back to camp. The gang re-forms at camp after 600 s with no player
  within 80 m.
- **Sessions**: the session key `gang = X Z` (world metres) sets the camp; `world.session` has `gang = 300 -20`, in the
  eastern forest band. The gang is grounded (`sim::GroundGang`: the lowest of 25 columns round the camp, so a tree's
  crown is not the floor) when a sim zone's window first holds the camp with its voxels, then stepped in that zone after
  the goblins. Its hits go through `DealDamage` as `DamageCause::Gang` (9; 8 is `Trap`) under `pve`, as the
  goblins'. `vortex_server` logs a `Gang:` line at exit.
- **Offline**: `--gang` camps the gang 16 m ahead of the player (gate G35).
- **Not built yet** (each a later stage's): goods dropped by fleeing members; the chief's attacks as rows. The item
  counters, the terrain operations, the Blind, the lookout's flank run and the `--bot-gang` run are `[foe-7]`'s.

## `[foe-4]` as built (2026-12-16)

The gang walks one loop of forest trail east of the village. No byte of it travels: the server and every client plan
the same trail and the same camps from the map.

- **The trail** (`voxel::SmugglerRoute`, `LandStructures::smugglers`, `PlanSmugglers` in
  `engine/src/voxel/internal/LandStructuresSmugglers.cpp`). The band is the village point plus x 180..450 and z -160..120.
  The planner works on 4 m cells: forest, dry, outside every other site. It looks for a camp near each of four
  aims and for two lookouts in the 40 m at the band's west edge, then joins the stops in one loop with A\* legs. The
  trail is smoothed and cut into points 1 m apart. With fewer than 3 camps the map has no gang.
  `voxel::CheckSmugglerRoute` states the rules; `vortex_land` prints the stops and exits 1 when a rule is broken.
  `kLandSmugglersGoldenHash` pins the trail of the tests' synthetic map and is part of `kLandGoldenHash`, so a client
  of another build is refused at the join. The map of `LandStructures.GoldenHash` has no trail: that hash did not move.
- **On the first land map**: 4 camps at (410, -102), (406, 66), (270, 78) and (270, -118), 2 lookouts at (200, 18) and
  (191, -33), 707 m of trail, a round in 1346 s (m).
- **On the ground**: the trail is worn earth 1.6 m wide (`LandSurface::Road`, so no plant grows on it). Each camp is
  a `LandStructureKind::SmugglersCamp`: a fire ring, a lean-to with three bedrolls, a cart, crates, kegs and a post with
  a crimson cloth. A lookout has no structure.
- **The route clock** (`sim::GangPlaceAt`, `engine/src/sim/internal/GangRoute.cpp`): the place is a closed function of
  `tick - delay`. A point takes 43 ticks (1.4 m/s), a camp 180 s, a lookout 60 s.
- **Materialise and park** (`sim::StepGangRover`): the gang stands in the world when a player is within 96 m
  of its place and a zone holds the voxels there. It is parked when no player is within 120 m. A fight, or
  on the march a member who lags more than 6 m, holds the clock: `delay` grows, so the gang goes on from where it stopped. A member who is out of place
  and comes no nearer for 15 s is put at its place. A gang
  parked for 600 s is whole again.
- **Re-forming**: 600 s after the leader (or the last member) falls, with no player within 64 m, at the camp farthest from every
  player. The clock is set to that camp. The members who fled are part of the new gang.
- **On the march** the members walk in file with the lookout 7 m ahead; at a camp they stand round the fire; at a
  lookout they look out over the grassland. In the last 8 s of a rest they line up for the trail.
- **Sessions**: the key `gangs` (0 or 1; it needs `generator = land` and excludes `gang`). `world.session` has
  `gangs = 1`. The `Gang:` line at exit ends with the place and the rover's counters.
- **Offline**: the world map has the same gang without a flag. `--camera gang-camp` and `--camera gang-trail` put the
  player there (gate G35).

Deviations from the plan above: one loop, not a set of routes; 3 or 4 camps, not 3-5; no cart moves with the gang (a
cart stands at each camp; the members carry packs); the goods at a camp are part of it, the loot falls with the leader
(`[foe-5]`).

## `[foe-5]` as built (2026-12-16)

The loot is 3 quests of the map (`sim::MakeQuestPlan`, ids 4-6) and 3 crates. None of it changes combat power.

- **The bounty** (quest 4, step kind `Bounty`; open from the start, no board first): when the leader falls, every living
  player within 30 m (`sim::kBountyMetres`) who hurt a member since the gang formed gets a tally and the smugglers' key.
  A player gets it once. `Server::Impl::LeaderFell` decides it in the tick of the kill.
- **The cache** (quest 5, after 4): the ruined hall nearest the trail. A player with the key who stands in it finds the
  count book (a page with lore) and the smugglers' **look**: their hood and a dun robe in place of the mage's hat and
  charcoal robe; the team's colours stay. `sim::LookOf` derives the look from the quests; `RosterEntry::look` (protocol
  42) shows it to every client.
- **The goods** (quest 6, after 4; step kind `Deliver`): 3 crates fall round the leader (`sim::GoodsSpots`: on the ground, in
  free air, apart). They are ordinary bodies: any player can carry one. A crate in the hands within 8 m of the tally
  board is taken and gives a tally. A crate that nobody holds for 300 s goes. A player who walks into another sim
  zone lets the crate go and it lies at the same place in the new zone (near the feet after a teleport); the crates on the
  ground go to the zone that holds their place when their own zone ends. Both are new bodies (`Server::Impl::MoveGoods`).
- **Order on the HUD**: a timed run while its clock runs; the goods for 300 s after the bounty; the cache; the chain; the bounty
  and the goods last. The bounty and the goods show everywhere, not only near the board.
- **Offline** the same rules run in `ShredborneGame::StepGoods` and `OfflineQuests`.

Deviations from the plan above: the cache is no cellar with a seal; the key is the quest's flag and the hall is open
ground. There is one look, not a cape trim and a staff glyph.

Tests: `Quests.TheSmugglersBountyOpensTheCacheAndTheGoods`, `RouteClock.TheGoodsLieOnFreeGroundAndNeverInAWall` (sim),
`QuestSession.TheSmugglersLeaderGivesABountyGoodsAndTheWayToTheCache`, `QuestSession.ACrateOfGoodsComesAlongIntoAnotherZone`,
`QuestSession.GoodsOnTheGroundOutliveTheirZone` (net).

## Fairness and sessions

- Server-owned: health, brain, throws, damage. Clients draw `GoblinStates` (with kinds) and `FoeThrow`. A foe's Shove,
  Root and Chill are zones issued with the zone lead (24 ticks), so the player's step predicts them: no correction.
- Every thrown area's ring is drawn before it lands, whatever the ping within the lead.
- Goblins in sim zones (characters.md "Goblins in sim zones") applies to the gang: every player near sees it; the zone
  that holds the gang's middle steps it.

## Stages

| ID | Stage | State | Commits (engine / game) | History |
|---|---|---|---|---|
| `[foe-1]` | **Balance fix (one slot).** The chief's size (`chiefHeight`, `chiefRadius`, `chiefScale`, `sim::GoblinSize`) and 360 health, the larger slam; goblins take each spell's own damage (splash, zone, scorch, direct, charge, Burning) through `SpellDamage`; the mana delay and ramp in `sim::ManaAt`; the Fireball's exponential charge curve (a tap 4 mana, a 2 s hold 12) and the server's cast rate in its own ticks (the owner's playtest of 2026-12-10); the HUD's dimmed refill; `--chief-ttk` (gate G32). No wire, no protocol, no player rule change; `SpellTableHash` changes. Est. 2-3 d | Built 2026-12-10, not reviewed by the owner (owner check 71) | branch `feature/foe-balance` | - |
| `[foe-2]` | **The foe framework.** `FoeKind`, `FoeDef`, attacks as data (the gang's rows), `FoeThrow`, the record's kind byte, `DamageCause::Gang`, party scaling; protocol 33. Est. 3-4 d | Built 2026-12-11 with `[foe-3]`, not reviewed by the owner (owner check 74); the chief's rows and the `FoeSet` rename left ("as built") | branch `feature/foe-gang` | - |
| `[foe-3]` | **The gang, offline and in a session at a fixed place.** The 5 roles, their attacks and telegraphs, the gang cap, fleeing, the camp (session key `gang`); `--gang` (gate G35). Est. 4-5 d | Built 2026-12-11, not reviewed by the owner (owner check 74); the terrain ops, the Blind, the item counters and `--bot-gang` left ("as built") | branch `feature/foe-gang` | - |
| `[foe-4]` | **Roving in the eastern forest.** The band, the camps and lookouts, the route set of forest trails, the route clock, materialise and park by zone, re-forming, the `gangs` key; G26 / G27 with a gang. Est. 4-5 d | Built 2026-12-16, not reviewed by the owner (owner check 88): "`[foe-4]` as built" | branch `feature/foe-roving` | - |
| `[foe-5]` | **Loot.** Bounty tallies, the key and the cache, carried goods (after `[pz-3]`). Est. 1-2 d | Built 2026-12-16, not reviewed by the owner (owner check 88): "`[foe-5]` as built" | branch `feature/foe-roving` | - |
| `[foe-7]` | **The gang's counters and the ground.** Every thrown item has an answer; the fire pot's pitch and fire and the keg's carve as integer ops; the Blind, the lookout's flank run and its aim; `--bot-gang` | Built 2026-12-17, not reviewed by the owner (owner check 95): "`[foe-7]`: the counters and the ground" | branch `feature/foe-tricks` | - |
| `[foe-6]` | **Tuning after the owner plays.** Health, damage, cooldowns, the mana delay. Small | Designed; the gang's times to kill measured 2026-12-18 ("The gang's members, measured") | branch `feature/foe-tricks` | - |

## `[foe-7]`: the counters and the ground (2026-12-17)

`[foe-3]` left the plan's answers to the thrown items for later. This stage builds them: every item a smuggler throws
has an answer that a player reads from the item itself. Numbers are in `sim/internal/Gang.cpp`.

**`[foe-7]`: the counters.**

| Item | Heat (a Thermal hit) | Cold (a Frost hit, or a Chill zone) | Force (a Pressure hit) | Lift zone (Updraft) | Shove or Impulse zone (Punch, Meteor Leap) | A new wall in the arc |
|---|---|---|---|---|---|---|
| Keg | goes off now, where it is; hurts the gang too | fuse out, no blast | flies 8 m straight away from the player, its fuse still burning (0.4 s at least after it lands); hurts the gang too | - | - | falls at the wall's foot |
| Net | burns in the air: no Root | - | - | - | - | hangs on the wall: no Root |
| Caltrops | burn in the air | - | - | blown away; the Chill ends 24 ticks later | - | fall at the wall's foot |
| Fire pot | burns in the air | its fire is quenched | - | - | - | falls at the wall's foot and burns there |
| Smoke | burns in the air | - | - | cleared | cleared | falls at the wall's foot |

- **One path.** A thrown item has an id from 2001 (`FoeThrow::id`), in the id space of the goblins and the gang. A keg
  is a target of `sim::RunScheduled`, and `sim::GangItemStoppers` gives the items that stop a projectile. So a spell
  finds an item with the code that finds a goblin, and `SpellDamage::goblin` or `SpellStats::stoppedGoblin` names it.
  The owner (the server, the offline game) notes each as a `GangCounter`; only `sim::StepGang` changes an item.
- **The aim needs no lead.** An item in the air stops a Thermal shot that passes within 0.9 m of any place it has
  between now and the projectile's arrival. The stopper is put on the aim.
- **The client** gets the changed item again as a `FoeThrow` with the same id and its `ThrowFate`. It replaces the first
  one, so the ring moves or goes. Root and Chill zones end through `ZoneCancel`.
- **Walls are cover.** A landing, a lingering fire and a keg's blast hurt only a body with a clear line (1 m over the
  ground) from the area's middle. A thrower with a wall in the first 80 % of its arc waits 20 ticks and looks again. A
  throw that meets a wall later has its ring where it really falls.
- **No new rule for a player's step**: the player rule revision stays.

- **Whose keg.** A keg that a player shoved or set off is that player's to every other player: `DealDamage` gets the
  player as its source and the cause Blast, so `pvp`, `friendly_fire` and the credit hold. The player who did it, and the
  gang's own kegs, stay `DamageCause::Gang`.
- **An early end** (`Server::Impl::EndZoneEarly`). A Root or Chill that has not started ends at its start tick: a client
  refuses an earlier end. A net that burns less than a round trip before its landing can still cost that player one
  small correction, because the client has predicted past the start. A joiner's baseline leaves such a zone out.

**`[foe-7]`: the ground** (`sim/internal/GangGround.cpp`). World operations only, so every peer applies the same integers.

- **The fire pot's pitch.** Where a pot breaks, one `MapMask` of `Map_Pitch` covers the open cells over the floor within
  1.75 m, up to 1 m up or down a slope. The fire rule of spread.md burns it: it lights timber and leaves beside it (never grass), and it
  burns out within `kPitchBurnoutTicks`. Its registry owner has a Pitchfall's backstop and no caster.
- **What it never does.** It fills no cell of a player or a body. It makes nothing when its disc meets a spawn area, or
  in a simulation with no fire rule. A pot's damage stays the ring's own (25 at the landing, 4 each 30 ticks): the pitch
  adds none (its registry owner names no spell, so the hazard scan leaves it out).
- **Cold on a pot's fire** also sends a `Map_Douse` over the ring.
- **The keg's crater.** A keg carves a sphere of 1.25 m with power 6 (earth, grass, planks; no stone wall falls at once).
  It goes through the server's cast queue with no caster, so the cast work budget and the byte budget hold for it.
  `QueuedCast::foe` marks it: it deals no damage, `BlowKeg` did. A doused keg carves nothing.
  A keg carves nothing that meets 6 m round a place where players wake (`sim::KegCarves`, `kKegWakeMetres`): offline the
  spawn, in a session its spawn and the 2 team spawns. Kegs thrown at a player who stood there dug a pit that it woke in
  again after each death, with no sight of the gang (G35 failed so).
- **A full edit store** refuses both, as it refuses a player's cast.

**`[foe-7]`: the Blind and the lookout.**

- **The Blind** is presentation: no status bit, no wire byte. Inside a smoke's cloud the HUD dims the picture by 60 %
  through `HudCanvas::DimBackground` (the present pass: no quad) and the status row says BLINDED. After the cloud it
  fades in 30 ticks (`sim::SmokeBlind`). The HUD itself stays bright, so the player still reads health and tells.
- **The flank.** After each smoke the lookout runs round its target at 4.4 m/s for 2.5 s. It changes the way round at a
  wall and after each run.
- **Room for every item.** The gang keeps 3 areas at once. The last free one goes to an item that is not out yet, so two
  potters do not keep the keg and the smoke away.
- **The guard.** For 5 s after a hit on the leader, the lookout turns to the player who dealt it. Its next smoke lands there.

**`[foe-7]`: the session check.** `vortex_server --bot-gang` (gate G45): two bots are put 16 m from the roving gang. They
take its attacks for 30 s, fight back for 30 s under loss and delay, then stand 70 m away until the fires are out. A snap that no teleport and no
respawn made fails the run.

## Contracts touched

| Contract | Change | Stage |
|---|---|---|
| Fight | goblins take each spell's own damage (the flat 25 goes); the chief's size and health; `DamageCause::Gang` | `[foe-1]`, `[foe-2]` |
| `SpellTable` / `SpellTableHash` (in `buildHash`) | `manaRegenDelayTicks`, `manaRampTicks`, `castBurst`, `fireballCurve` | `[foe-1]` |
| Charged casts and the overcharge | the charge comes from input levels; the Fireball's damage, area and mana follow its charge curve, the other spells' cost does not change with the charge; holding is not casting | `[foe-1]` |
| Cast capture | the server also limits captures in its own ticks (`castBurst` 2, then one a gap; `CasterState::rateTick`) | `[foe-1]` |
| Wire format (`kProtocolVersion`) | 33: `GoblinRecord::kind` (23 B), `FoeThrows` 32, `GoblinAction` 5-11, `DamageCause::Gang` 9 | `[foe-2]` |
| Wire format | 42: `RosterEntry::look` u8 (9 B a player) | `[foe-5]` |
| Wire format | 46: `FoeThrow::id` u16 and `fate` u8 (37 B a throw); a changed item is sent again with its id | `[foe-7]` |
| Quests (`kQuestPlanRevision`) | 2: quests 4-6, the step kinds `Bounty` and `Deliver` | `[foe-5]` |
| Movement (`kPlayerRuleRevision`) | none: Root, Chill and Shove reach players as zones, which the rule already reads | - |
| Integer ops | the fire pot's pitch and ignition, the keg's carve: server ops through the stream, as spells' | `[foe-3]` |
| Land golden hashes | the smugglers' camps (a land structure type) and the route set are planned from the bake (`kLandStructuresGoldenHash` moves; a route hash joins the land hashes) | `[foe-4]` |
| Verification | `Chief:`, `Gang:` lines, their judges and planted faults | `[foe-1]`, `[foe-3]` |

## Cost on the UHD 620

| Item | Cost (e) | Measured by |
|---|---|---|
| `ManaAt` with the ramp | a few integer operations; no per-tick state | `Magic:` lines unchanged |
| The chief's larger capsule | none measurable | `Goblins:` exit line's step max |
| The gang's brain | as a goblin: 2-5 us per member per tick while simulated; 6 members 30 us; a parked gang under 1 us (e) | `Gang:` exit line: step max us |
| Throws | one `FoeThrow` (24 B) per throw, about 1 a second per gang in a fight; area damage tests per landing | `Sync:` lines |
| Fire pots and kegs | ops as a small Pitchfall (25-60 B) and a blast (0.3-1 KiB) | `Sync:`, `Ticks: server:` |
| GPU | 6 figures (characters.md: about 0.02 ms each near), rings as HUD-free ground decals in the particle budget, the smoke puff as fog.md's | `GPU particles`, `GPU composite` with `--gang` |

## Tests and headless checks

| Test | Proves |
|---|---|
| `Mana.DelayThenRamp` | no gain for 60 ticks after a cast, the ramp's closed form equals a tick-by-tick sum, then 15 a second; cap at the pool |
| `Mana.AFullFireballFromAnEmptyPoolEvery138Ticks` | from an empty pool a fully held Fireball (12 mana) is affordable 138 ticks (2.3 s) after the last cast, a tap (4) after 104; a hold changes no caster state, so it refills as an idle caster does |
| `FireballCurve.GrowsExponentiallyWithTheHold` | the curve's tap and top (splash 8 and 4 mana, 60 and 12, x 1.5 area), a constant ratio a 12-tick step, damage a mana growing with the hold, more than 2x at the top, never 100 to a player |
| `CastRate.ALateBurstIsCapturedAtTheServerRate`, `Magic.ABurstOfLateSpellEdgesIsCapturedAtTheServerRate` (net) | 16 late Spell edges spaced by the gap in their own ticks, arriving in one server tick: at most `castBurst` (2) captured; a steady one a gap always passes; offline unchanged |
| `Stream.AHeldStreamDrainsAFullPoolInAFewSeconds` | Molten Pour's stream runs about 5.2 s from a full pool with no refill between its pulses |
| `GoblinSize.ChiefIsLarger`, `GoblinSize.TheChiefNeedsItsHeadRoom` | the chief's capsule in the step, the ray, the stoppers and the blast test; a 1.4 m gap stops it |
| `GoblinDamage.SpellsDealTheirOwnDamage` | each spell's damage to a goblin equals its damage to a player in the same place, charged and overcharged |
| `GoblinDamage.BurningReachesGoblins` | 8 a second for the spell's burn, one at a time |
| `ChiefTtk.WithinTargets` (VortexSimTests) | a pilot fights the chief with each spell spammed and with the good-play script: the times of the table within 15 %, Fireball spam >= 10 s, held Fireballs in 60 % of the taps' time |
| `GangTtk.EveryMemberDiesToOnePlayer` (VortexSimTests, `[foe-6]`) | the same pilot against each gang member alone with the Fireball tapped, held and the Shatter Spike: each dies, no cast refused, the leader lasts longest; prints the times |
| `--chief-ttk` (game, offline) | logs `Chief: <spell> killed in T s with C casts, mana M` for each row; `Expectations: N met, 0 failed` |
| `G --frames 1600 --goblins --land assets/world --screenshot g28.png` (G28) | still passes: villagers N >= 5, goblins kill K >= 1 (a goblin of 50, not the chief), hits H >= 1; the chief looks larger |
| `Foes.*` (`[foe-2]`, built) | the kinds and ids of a set (`FindFoe`), the gang's capsules; party scaling once at first sight, x 3.25 at most, a lone player meets the chief of `[foe-1]` |
| `Gang.*` (`[foe-3]`, built) | each hit comes after a wind-up of 0.4 s or more (a throw's after its landing); no hit over 45; fire, keg, cleave, smoke and net all used; at most 3 areas; Root, Chill and Shove issued at least the zone lead ahead; a thrower killed in its wind-up never throws; the leader's fall makes the others flee and the gang re-forms after 600 s; a keg blows at its fuse's end only; two runs are the same |
| `GangCounters.*` (`[foe-7]`) | real casts at real items: Frost douses a keg, a Fireball sets it off where it is and hurts the gang, a Punch shoves it 8 m with its fuse, a Fireball burns a net in flight with no lead, a Barricade Wave stops a lob, wind clears smoke and caltrops, frost quenches fire, a wall is cover and holds the throwers |
| `GangGround.*` (`[foe-7]`) | a pot's pitch spares the player's cells, lights timber and burns out within the bound; none near a spawn area or without the fire rule; cold puts it out |
| `GangSession.ABurntNetEndsItsRootOnTheClientAndAJoinerGetsNoEmptyZone` (`[foe-7]`) | a Root cancelled before its start is gone on the client, and a joiner's baseline holds no empty zone |
| `GangSession.TheGangsCratersAndFiresAreTheSameOnTheClient` (`[foe-7]`) | kegs and pots in a session: the client's world hash equals the server's, and the carve hurts no smuggler |
| `Gang.TheLookout*`, `Gang.ASmokeBlindsInsideItAndFadesAfterIt` (`[foe-7]`) | the flank run, the smoke on the player who hit the leader, the Blind's fade |
| `GoblinWire.TheKindByteClosesTheRecord...`, `GoblinWire.FoeThrowsRoundTrip...` (net) | the 23 B record, the 37 B throw, the refusals, `DamageCause::Gang` in a kill notice |
| `GangSession.TheGangHurtsThroughDealDamage...` (net) | the server's gang hurts a client's player as `Gang` (not `Goblin`), the client sees the members' kinds and every throw before it lands |
| `G --frames 2400 --gang --land assets/world --screenshot gang.png` (gate G35) | `Gang: offline script: 6 members, throws T, hits H, killed K, fled F, ...` with T >= 3, H >= 1, K >= 1; `Expectations: N met, 0 failed`; look at `gang.png` |
| `vortex_server --session=world.session --land assets/world --clients 2 --bot-gang --loss 0.05 --delay-ms 40 --jitter-ms 30` | `hashes equal`; entities agree; `Fight:` damage by cause `gang`; 0 snaps |
| `GangRoutes.StayInTheEasternBand` (`[foe-4]`) | on a synthetic map: every camp, lookout and route point inside the band, 180 m or more from the village middle, outside the castle event zone; camps keep their spacing. The planner runs the same check (`voxel::CheckSmugglerRoute`) on every map and drops a trail that fails; gate G35 needs the trail of the real map |
| `RouteClock.ParkAndMaterialiseAgree` (`[foe-4]`) | a gang watched for a whole round and one parked in between, in two worlds, stand at the same place in the same order |

## Rejected alternatives

| Rejected | Reason |
|---|---|
| A cooldown on the Fireball alone | the owner asked for a mana delay; a delay for every spell rewards a planned fight over spam with any spell |
| Mana that drains in proportion to the spell's damage | a second economy to read; cost plus delay is simpler |
| Health x 3 with no size or damage change | Shatter Spike and Rebar Lance would still kill it in 1.0 s (66 a cast, 6 casts); the flat 25 is the real fault |
| Gangs at fixed spawns | the owner asked for roving gangs; the route clock makes them rove at no cost while no one is near |
| Gangs that loot players | no inventory exists, and losing what you carry is not fun in a sandbox |
| A random route | the spread rule "no randomness" holds; routes come from the map, start offsets from the seed |

## Open questions (each with the recommended answer)

1. **How long is the mana delay?** Recommended: 1 s, then a 1 s ramp (60 + 60 ticks); tuned in `[foe-6]`.
2. **The same delay for movement spells?** Recommended: yes, one rule; Dash and Updraft cost the same mana, and a
   player who moves then fights sees the same bar.
3. **Does the chief scale with the party?** Recommended: yes in `[foe-2]`, +75 % per extra player within 30 m, at most
   x 3.25, set once when it first sees a player.
4. **A boss health bar?** Recommended: yes, a HUD bar when within 20 m of the chief or the gang's leader, from the
   blood stage today and from a health byte in the record with `[foe-2]`.
5. **Fireball at 10 mana: too dear for the basic spell?** Decided by the owner's playtest of 2026-12-10: a charge curve
   instead, a tap at 4 mana and a full hold at 12 (magic.md "The Fireball's charge curve"); a goblin of 50 dies to one
   held ball or about 5 taps.
6. **Do smugglers fight goblins?** Recommended: only by accident (areas hurt whoever stands there); no brain targets
   the other kind.
7. **How many gangs?** Recommended: one in the world, more when the map grows (`gangs` key).
8. **Can a gang come into the village?** Recommended: no; its band ends about 180 m east of the village middle, and
   the brain does not chase a player farther than 60 m out of the band (the village is the safe spawn hub).
11. **Which side is "right"?** Recommended: east, the right of the map with north up (the forest region 4 east of the
    grassland); the owner may name another side, and the band is one rectangle in the route planner's data.
9. **Do kegs break structures?** Recommended: yes, a blast of power 6 as the Cast button's; idle regeneration heals it.
10. **Loot with power (mana potions)?** Recommended: no; tallies, keys and looks only (puzzles.md).
