# Fight rules (M2a)

[[../../../00 Docs Map|Docs map]] · [[rules|rules seam]] · [[networking|networking]] · [[magic|magic]] · [[../notes/net|net notes]]

| | |
|---|---|
| Status | Built ([wp-7], 2026-11-23; the owner's taste check pending) |
| Decided | Us, 2026-11-23 (the owner may veto): decisions 1-20 of the [wp-7] task pack |
| Next | [wp-8] (fight feel under authority) |
| Open | the owner's taste check |
| History | - |
| Marks | code read at engine `85bf73b`; built on `b2f4cd5` ([wp-6]) |

The sandbox becomes a PvP game: players have health, blasts, falls, lava and the void hurt them, the dead respawn
at their team's spawn after 3 s, two teams play one round to a score limit (team deathmatch) or until a tower
falls (the Felling duel), and the HUD shows all of it. Bots fight too, and `Shredborne --practice` plays a round
against them offline through an in-process server.

## Decision

1. **Server-only rules.** Health, damage, death, respawn, charges, teams, score and the round are decided by the
   session server only (`net::Server`, `engine/src/net/internal/ServerFight.cpp`). Clients show what the owner
   block, the remote record and three messages (`Roster`, `RoundUpdate`, `KillNotice`) say. Nothing of it is
   predicted except "a dead player does not move". Integers wherever a test pins a value.
2. **`vortex.sim:combat`** (`engine/src/sim/Combat.cppm`, `internal/Combat.cpp`) holds the rules: `FightRules`,
   `FighterState`, the damage functions and the round machine `sim::Round`. GPU-free and network-free.
   `net::Server` owns one `FighterState` per slot and one `Round`; the offline sandbox owns none.
3. **Modes**: the session key `mode = sandbox | deathmatch | felling | siege`, default `sandbox`. A sandbox session is
   today's game (no teams, no damage, unlimited charges, no round): `sim::SandboxRules()`, whatever the other fight
   keys say. Every session file from before (`drill`, `arena250`, `playground`) is a sandbox. `deathmatch`: the
   first team to `score_limit` credited kills wins. `felling`: as deathmatch, and releasing the enemy tower's
   crown wins at once. `siege` (section "Siege"): team 2 attacks Hollowkeep, team 1 defends its sanctum.
4. **One round per session.** After `Ended` the server logs `Round: session over at tick T`; with `end_session = 1`
   (the default of a fight mode) it disconnects every peer and stops ticking; a listening `vortex_server` then
   exits 0 (a live install's wrapper starts the next session). No region reset. The game's client, closed after
   its round `Ended`, keeps the result on screen with `SESSION OVER`, logs `Session: the round is over, the server
   closed the session` and exits 0 (a close in any other phase is still `Disconnected from the server`, exit 1).

## Rules

- **Health 100.** Friendly fire at a quarter (`friendly_fire`, "Friendly fire" below), self-damage off.
- **Respawn 3 s** (`respawn_ticks`, 180) at the team spawn; then 2 s (120 ticks) of spawn protection (no damage
  taken), ended by the player's first cast.
- **Charges**: 3 at most (`max_charges`), one back every 72 ticks (`charge_ticks`), the 15-tick cooldown kept as
  the burst limit. A cast edge at capture: dead -> `CastRejection::Dead`; no charge -> `NoCharge`; else one charge
  is spent and the cast queued. No refunds (a cast refused later, Missed or Outside, keeps its charge spent).
  Charges are spent in `Countdown`, `Live` and `Ended`; the warmup's casts are free.
- **Death and the movement rule.** A dead player is not stepped (the server skips `sim::StepPlayer` for it; it
  stays where it died, velocity zero); a cast edge of a dead player is refused `Dead`, a crate or jump edge does
  nothing. The client stops predicting while its owner block says dead. A respawn is a teleport by the server:
  `PlayerState{spawn feet, velocity 0, flags 0, cooldown 0, lastButtons = kPlayerButtonMask}` (no edge until a
  button is released: a held click never fires at the spawn). The owner block's `lifeSeq` (+1 per spawn) tells
  the client: a new `lifeSeq` takes the snapshot's owner state and replays the inputs after it without counting a
  correction or a snap. `StepPlayer` is unchanged: `sim::kPlayerRuleRevision` stays 1. As built after the review:
  the client records the new life when the snapshot arrives and takes it in `Reconcile`, once a snapshot of that life
  has its events applied (the replay steps on the terrain the server stepped); until then the player is not stepped,
  as while dead. Over a reach that is not current the state is taken as the held path takes it and the replay waits
  for the resume. A death keeps the inputs predicted after its snapshot (with the frozen state) and drops a pending
  resume, so a respawn sooner than the client's lead replays them once. An input of the dead time (its tick at or
  before the life's start, `FighterState::lifeStartTick`) that reaches the server late is not of the new life: its
  cast edge is refused `Dead` and nothing else of it acts.
- **Warmup.** Until `min_players` players are on both teams the round waits; the players already there walk and
  cast freely (no damage, no charges). They are on their teams (a joiner starts at its team's spawn) but not
  spawned (`FighterState::spawned` false, owner flag `kSpectator`). As built: the pack froze warmup players; they
  move, because a joiner waiting frozen is no fun and the client predicts them like any player.
- **Drowning** ([swimming.md](swimming.md) "Breath"): 10 health a second with no breath left, in every round phase and in the
  open world; `DamageCause::Drown`.
- **Environment damage** (server, after each player's step, slot order, `Live` only): a **fall** - on the tick a
  player becomes `OnGround` after a step that began in the air, `s = floor(-velocityBefore.y * 100)` cm/s, damage
  `min(25, (s - 1253) * 11 / 100)` when `s > 1253` (an 8 m fall; the regulation of 2026-12-01, "Regulation"); **lava** - the voxel at `feet - 0.05 m` or `feet + 0.2 m` is
  the material `lava`: 20 every 15 ticks (the first at once); **void** - feet below the region's height minimum
  + 2 m: 999. Causes `Fall`, `Lava`, `Void`.
- **Kill credit.** A death by `Blast` credits its source when it is an enemy (friendly fire credits nobody; self damage is never dealt). A
  death by `Fall`, `Lava`, `Void` or `Crush` credits the last enemy who damaged the victim within 300 ticks; else
  nobody. A credited kill: the killer's kills + 1 and its team's score + 1. Every death: the victim's deaths + 1.
  A leaving player is nobody's last attacker any more and its queued casts still carve but hurt and credit nobody
  (the slot goes to the next joiner); a credit never goes to the victim's own team.
- **Teams** 1 and 2. A joiner goes to the team with fewer players, ties to team 1; a peer that leaves frees its
  place; teams are never rebalanced mid-round. Team spawns are the session keys `team_spawn_1 = X Z`,
  `team_spawn_2 = X Z` (metres, at least 4 m inside the play bounds). The feet go to the ground under
  `(X + ox, Z + oz)` (a downward `World::Raycast` from the region's height maximum), `(ox, oz)` 2 m on a ring of 8
  (`k` = the team's spawns so far mod 8, 45 degrees apart, from an integer table), plus 0.05 m; a miss uses
  `(X, Z)`, then the template's spawn. The Welcome's spawn is the joiner's team spawn.
- **The damage entry** is `Server::Impl::DealDamage(const sim::DamageEvent&)`: blasts, the environment and later
  spells and crush go through it, so kill credit, the kill feed and the score have one path.
- **Session keys** (`net::ParseSession`): `mode`, `team_spawn_1`, `team_spawn_2`, `score_limit`, `round_seconds`
  (1..3600), `respawn_ticks`, `charge_ticks`, `max_charges` (0..9), `min_players`, `countdown_ticks`, `end_ticks`,
  `tower_1`, `tower_2`, `end_session`, `hold_seconds` (1..600, siege), `friendly_fire` (0..1000, every mode) and, for a
  sandbox, `pve` and `pvp` (server keys: no wire byte). Refused: a fight mode without both team spawns, a spawn or tower less than
  4 m inside the play bounds, felling without both towers, `charge_ticks` 0 with charges, `max_clients` above 64
  (the `Roster`'s bound), siege without `template = hollowkeep`. `FormatSession` writes
  them only for a fight mode. The sessions `duel.session` (2v2 deathmatch, G22), `felling.session`, `hollowkeep.session`
  (siege) and `hollowkeep-dm.session` (a deathmatch at the castle).

## Damage

A blast hurts every other living player within reach (a team mate or a party member takes friendly fire's share in
`sim::ApplyDamage`), computed in `sim::ResolveAction` (rules.md
"Outcome") with `sim::BlastDamageAt`, in integer millimetres:

- centre `c = llround(centreQ * voxelSize * 1000 / 16)` per axis; feet `f = llround(feet * 1000)`;
- the capsule's axis runs from `f.y + r` to `f.y + h - r` (`r` = 300, `h` = 1800 for the default tuning); `dy` is
  the distance of `c.y` outside it (0 inside); `d = ISqrt64(dx^2 + dz^2 + dy^2)` (floor);
- `s = max(0, d - r)` (the distance to the capsule's surface); damage `= 42 * (1200 - s) / 1200` when
  `s < 1200`, else 0 (60 before the regulation of 2026-12-01; the worked numbers below keep 60).

A cast's ray also meets the capsules of the living enemies of its caster (`AimRules::playerRadius` /
`playerHeight`, the session rules only; a player is a `CharacterVirtual` with no body): an enemy nearer than the
terrain and the bodies takes the blast where the ray meets its capsule, with the terrain radius, so 60 at the
surface. Server only: the aim is never predicted, so nothing on the wire changes.

No occlusion: walls within 1.2 m are carved by the same blast. Worked numbers (`Combat.BlastDamageFallsLinearlyToZeroAt1200mm`,
feet at y 10 m, 0.125 m voxels): centre at the feet - 60; 0.5 m aside at y 10.75 m - surface 200 mm, 50; 0.75 m
aside - 450 mm, 37; 1.5 m aside - 1200 mm, 0; above the head at y 12.5 m - `dy` 1000, surface 700 mm, 25. Falls
(`Combat.FallDamageStartsAtEightMetresAndStopsAt25`): -12.52 m/s 0, -14 m/s 16, -17.72 m/s 25, -30 m/s 25.

### Regulation (decided 2026-12-01)

The owner: "basic spell regulation (reduce destruction and damage), remove/reduce fall damage". Decided:

- **Damage about 30 % less.** The blast's centre 60 -> 42 (`FightRules::blast`). Every spell's hit
  (magic.md "Regulation"): Rebar Lance 30 -> 21, Meltdown Beam 45 -> 32, Shatter Spike 25 -> 18, Punch 25 -> 18,
  the splashes of Molten Pour and Pitchfall 20 -> 14, Wildfire's scorch 20 -> 14, Firestorm Sweep 15 -> 11, Meteor
  Leap, Rune Trap and Permafrost Climb 15 -> 11, Flash Freeze 10 -> 7; pitch 15 -> 11 HP/s, Burning 8 -> 6 HP/s, the
  hazard cap 15 -> 11 HP/s, the hot-contact scan every 6 -> 9 ticks. Measured by `Regulation.BarSpellsHitHarderThanTheBlast`.
- **Falls.** None under 8 m (`fallSafeCmS` 886 -> 1253 cm/s), at most 25 for any fall (`fallMaxDamage`). Before: a
  4 m fall began to hurt, 8 m took 40, 10 m 56, 16 m 97, 40 m 210. After: 8 m 0, 10 m 16, 12 m 25 and every longer
  fall 25 (`Regulation.FallsUnderEightMetresAreFreeAndAnyFallTakesAtMost25`). Fall damage is the server's
  (`Server::Impl::EnvironmentDamage`), not `StepPlayer`'s: `sim::kPlayerRuleRevision` stays.
- **Revised the same day** (the owner: friends say the LMB blast feels better than the bar spells): the blast stays at
  42 and is the baseline; the spells' damage is restored and raised above it (magic.md "The owner's revision"): Rebar
  Lance, Shatter Spike, Punch, Meteor Leap, Pitchfall and Wildfire 45, Meltdown Beam 60 + Burning, Firestorm Sweep 30
  + Burning; pitch 15, Burning 8, the hazard cap 15 HP/s again. The falls stay as above.
- A sandbox session deals no damage between players unless it has `pvp` ("Open-world PvP" below; `world.session`, the
  owner's live server, has it since 2026-12-09): these numbers act in the fight modes, `--practice` and open-world PvP.
  The destruction cut (magic.md "Regulation") acts everywhere.

### Open-world PvP (decided 2026-12-09)

The owner, after a 4-player playtest on the live server: "Punch somehow moved the caster forward and then back to its
origin with no effect on the target; PvP doesn't work while players are not in the same team". Two faults:

1. **No effect.** The open world (`world.session`) is a sandbox: every player outside the castle event has no team
   (`kNoTeam`). No team was nobody's enemy (`Hostile`, Punch's fist test), an Enemies zone of a caster of no team
   acted on no player of no team (mask `0xFE`), and `DealDamage` took a player's damage only in a `Live` round.
2. **The snap-back.** A player who walked out of the castle event kept team 2 on its client: the server set its team to
   none, but the roster that said so went inside `CastleScope` to the event's members only. Its client then read the
   Punch's Shove (mask `0xFE`, the caster standing in its own capsule) as acting on it, predicted the push forward, and
   the server, which did not push it, corrected it back.

Decided (the recommended answer; it replaces open-world.md's "no damage between players" for a session with `pvp`):

- **The session key `pvp`** (sandbox only; `FightRules::pvp`, a server key with no wire byte). With it, two players of
  no team are enemies (`SpellCast::pvp`, `Hostile`): a projectile or a fist stops at the other, its Enemies zones act
  on the other (`ZoneTeamMask` gives `0xFF`), and `DealDamage` takes a player's damage to another player outside a
  round. A party stays friends (Hostile; its members take only friendly fire's share). The LMB blast hurts with the
  fight modes' rule (`FightRules{}.blast`, 42 at the centre) and its ray meets the other players' capsules. Falls,
  lava and the void stay harmless in the open world. A cast ends the spawn protection. The dead respawn at the village
  after `respawn_ticks`, and health comes back slowly (1 a second after 5 s without a hit that took health), as with
  `pve`. Kill credit counts (never to a party member of the victim), the score does not (no round). Charges stay
  unlimited (a sandbox), so the cast gap and mana pace a fight. The castle event keeps its teams and rules inside the
  dome; a player who leaves it has no team and no side. `world.session` has `pvp = 1`.
- **A zone spares its caster's party** (`Zone::spared`, `sim::kZoneSpared` = 4 players, slot + 1): an Enemies zone of
  a player lists the caster and the living members of its party at the cast; `StepPlayer` (`PlayerZones::player`), a
  zone's damage and a rune's trigger skip them whatever team bit they read. A stale team can no longer push a caster
  with its own spell. The list holds slots: a member who joins the party (or respawns) after the cast is not spared,
  and a slot taken by a new player while the zone lives is (zones last seconds). Protocol 31 (`ZoneStart` +4 B),
  player rule 10.
- **The leaver's roster.** `CastleMoved` sends the leaver the world's roster at once, outside the event's scope.

Pinned by `Fight.APunchInTheOpenWorldHitsAnotherPlayerAndNeverItsCaster` (two clients, with and without `pvp`: the
target shoved and hurt, the caster with no correction), `Magic.APunchUnderPvpHitsAStrangerAndSparesTheCasterAndItsParty`
and `EventZone.AWalkInTransfersAtTheBandWithNoCorrection` (the leaver's roster says no team).

### Friendly fire (decided 2026-12-09)

The owner: "add reduced friendly fire damage also". Decided:

- A team mate (the same team, or in the castle event the same side) and a party member take
  `amount * friendly_fire / 1000` of a player's damage, rounded down (`sim::ApplyDamage`, `DamageResult::friendly`).
  The session key `friendly_fire` (0..1000, default 250: a quarter; 0 turns it off for an arena). Integers only.
- Friendly fire marks no hit, sets no last attacker and credits no kill (not the friend, and not an enemy who hit the
  victim before). Self-damage stays off.
- It reaches team mates through area damage only: the blast's reach, Wildfire's scorch, Firestorm Sweep, the splashes,
  Burning and hot matter (their skips of the caster's team are gone; `DealDamage` scales). A projectile or a fist never
  stops at a friend, and Enemies zones (with their damage) never act on one. In the castle event the attacker sides
  share team 2 and are enemies by side, so they now take each other's area damage whole (before: none of it).
- Charged casts still never kill from full health: friendly fire only takes less.
- `Server::Stats::friendlyHits` counts the friendly events that took health, `partyDamageBlocked` the party events
  that took none.

Pinned by `Combat.FriendlyFireTakesAQuarterAndSelfDamageNothing`, `PartyNet.AnInviteMakesAPartyAndMembersTakeOnlyFriendlyFire`
(250 and 0), `CastleEvent.RespawnDelaysFollowTheSidesAndAttackerSidesHurtEachOther` (the own side takes a quarter) and the
sim tests whose ally now gets whole events (`Rules.ABlastDamagesEnemiesInRangeOnly`, `Magic.PitchBurnsThenExpires`,
`Magic.SlagBurnsOnContactUntilItSets`; the cast golden hash is re-pinned for the same reason, its ops unchanged).

Damage counts only in a `Live` round (or under `pvp` in the open world): `Countdown` and `Ended` carve but never hurt. A blast at a player's feet
leaves it in the crater; a second blast at the crater's floor takes less (the rim stands between).

## Round

`sim::Round` (`sim::StepRound`, `sim::ScoreKill`), server-only; `RoundUpdate` carries it.

- `Warmup` until `min_players` players are on teams and both teams have one -> `Countdown` (`countdown_ticks`,
  300): every player respawned at its team spawn, health and charges full, kills, deaths and scores 0 ->
  `Live` (`round_seconds`, 480 s) -> `Ended` (`end_ticks`, 600; nobody takes damage, casts still carve).
- Win: a team reaches `score_limit` (15), Felling's crown (the enemy's crown under 20 % of its voxels, checked
  every 30 ticks; both at once: the higher score, else a draw), or a team has no players for 1800 ticks in `Live`
  (forfeit). At time out the higher score wins; a tie goes to overtime: the next credited kill wins, at most 3600
  more ticks, then a draw (winner 255).
- A joiner in `Countdown` or `Live` spawns at once.
- **Felling** (`sim::BuildFellingTower`): each team's tower at `tower_1` / `tower_2` - a 4 x 1.5 x 4 m stone base
  1 m into the ground, a 2 x 10 x 2 m brick shaft, a 3.5 x 2.5 x 3.5 m brick crown - applied at the server's start
  after the template's operations, as stream operations (joiners get them through chunk sync), and built again
  (the same boxes) when the round goes `Live`, so a crown cut by the free warmup casts stands whole. The load check
  releases the crown when the shaft is cut (`Felling.CuttingTheShaftFellsTheCrown`); a blast 6 m away leaves it
  standing.

Log lines (G22 reads them; docs/verify.md): `Round: phase <Warmup|Countdown|Live|Ended> at tick T (players A + B)`,
`Kill: tick T slot V (team X) by <Blast|Fall|Lava|Void|Crush>, credit slot K` (`credit none`), `Round: team N wins
A-B by <score|time|felled|forfeit> at tick T (<mode>)` or `Round: draw A-B at tick T (<mode>)`, `Round: session over
at tick T`, and `Fight: kills K, deaths D, damage events E, damage H hp, refused dead X, no charge Y, respawns R`.

## Siege

Hollowkeep (fortress.md) as a session: `template = hollowkeep` on `generator = land`, `mode = siege`
(`engine/tools/server/sessions/hollowkeep.session`). Decided by us, 2026-11-27.

**Replaced in part (2026-12-02, the owner's request; castle-siege.md "The event").** The event will run on the world
server: players walk in across the event dome (no start spawn), the first side to hold the hall defends, defenders
respawn at 4 points inside and attackers at 5 points round the castle, and a compass shows defenders where the siege
happens. Of the rules below, these are replaced when `[castle-6]` lands: the two fixed teams (sides come from parties,
the defenders from the hall claim), the team spawns at the join (nobody spawns at the start) and the respawns at the
team spawn (the spawn points). The sanctum and the continuous hold stay.

- **The template in a session.** `sim::BuildRegionTemplate` runs `sim::HollowkeepTemplate` on the region's baked map
  (the server's; the land generator stamps the castle's voxels on both sides). The server replicates the portcullis
  and the guardroom's lever as mechanisms (`EntityKind::Mechanism`, built whatever the `mechanisms` key says), the
  props as server bodies (`EmitObjectSpawn`, as the playground's crates) and the lights as `EntitySpawn` of kind
  Light. Props and lights outside the play bounds are left out; a portcullis, lever or sanctum outside them stops the
  server ("no site"). The offline `--land` game builds the same template itself (no change).
- **Teams.** Team 1 (blue) defends, team 2 (red) attacks (`sim::kSiegeDefenders`, `kSiegeAttackers`). The joiner's
  team, the spawns and the respawns are the fight's rules above. The server refuses to start when a team spawn's
  spawn area (6 m round it, `sim::SpawnAreasOf`) meets the sanctum: the attackers' spells would be refused there.
- **The sanctum** (`RegionTemplate::sanctumMin` / `sanctumMax`, `sim::InSanctum`): the keep's ground-floor room, a
  voxel box 9.5 m square round the keep's middle (the shell's inner faces less 0.25 m), from 0.5 m under its floor
  to 4.5 m over it. A player is in it when the voxel of its feet (`World::WorldToVoxel`) is in the box: a server
  decision only, never predicted.
- **The hold.** Each `Live` tick the server counts the living players of each team in the sanctum
  (`TeamsInSanctum`). A tick with an attacker and no defender inside holds it; the hold starts at that tick
  (`Round::holdSince`). Any other tick breaks it (a defender comes in, or the last attacker leaves or dies), and the
  next hold starts from 0: the hold is continuous, not cumulative. A hold of `hold_seconds` (30 s, 1800 ticks; the
  hold's first tick counts) wins for the attackers, `RoundEnd::Held`. `round_seconds` running out wins for the
  defenders (`Time`, no overtime). Kills count in the score but never end a siege. Forfeit is as above.
- **Why continuous.** A cumulative hold lets the attackers win by many short raids that the defenders already
  answered; a continuous one makes the defenders' answer (enter the room) count at once, and the HUD can show one
  number.
- Log lines: `Hollowkeep: keep at ..., sanctum ...` at the start, `Siege: the attackers hold the sanctum from tick T`,
  `Siege: the hold broke at tick T after S s`, and the round's lines with `by held`.
- **Checks.** `Siege.*` (sim: the rule; net: the template replicated with agreeing entities and equal hashes, a
  teleported attacker's hold wins). `vortex_server --session=engine/tools/server/sessions/hollowkeep.session --clients 4
  --fight --until-round-end --require-winner --round-seconds 60` ends with the defenders' win by time (the bots do not
  go for the sanctum).

## Wire

Protocol 11, the only bump in WP4-WP8 (`net::kProtocolVersion`; the values in notes/net.md section 2):

| What | Bytes |
|---|---|
| `Welcome` after the probes | `mode u8` (<= 2), `maxHealth u8` (>= 1), `maxCharges u8`, `chargeTicks u16`, `respawnTicks u16`: +7 B |
| Owner block after `castRejected` | `health, charges, chargeTicks, flags, respawnTicks, lifeSeq, hits`, u8 each: +7 B (`kSnapshotOwnerBytes` 39; 44 since [mech-1] adds `lastUseTick`, `useResult` after them). Ticks left clamped to 255; flags `kDead` 1, `kProtected` 2, `kSpectator` 4, `kLeashed` 8 (protocol 30; more refused) |
| Owner block after `hits` (protocol 25) | `killSeq u8`: +1 per kill the owner's damage made (a credited player kill in `StepFight`, a goblin kill in `DealGoblinDamage`), wrapping; the client shows the kill marker when it changes (`kSnapshotOwnerBytes` 64) |
| Owner block after `killSeq` (protocol 41) | `breath u8`: 255 full, 0 none left ([swimming.md](swimming.md) "Breath"; `kSnapshotOwnerBytes` 66) |
| Remote record after `flags` | `fight u8`: bits 0-6 health (at most 127), bit 7 dead (`kSnapshotPlayerBytes` 17) |
| `Roster` (21) | `type, count u8` (<= 64), per player `slot u8, team u8` (<= 2), `kills u16, deaths u16`: 2 + 6 B each (the side, area and look tags of later protocols: notes/net.md); duplicate slots refused; at most one per tick (sent at the end of `StepFight` when a kill, join, leave or the round start changed it) |
| `RoundUpdate` (22) | `type, mode, phase, phaseEndTick u32, score1 u16, score2 u16, scoreLimit u16, winner u8` (0, 1, 2, 255), `end u8` (<= 4), `overtime u8` (<= 1): 16 B; protocol 16 (siege) adds `holdSince u32, holdTicks u16` (22 B), mode <= 3, end <= 5 |
| `KillNotice` (23) | `type, tick u32, victim u8` (a slot), `killer u8` (slot + 1, 0 none; never the victim), `cause u8` (1..5), `flags u8` (`kCredited` 1): 9 B |

`CastRejection` 4 `NoCharge`, 5 `Dead` (`kMaxCastRejection` 5). `DamageCause` 1 `Blast`, 2 `Fall`, 3 `Lava`,
4 `Void`, 5 `Crush` (reserved for [si-2]; nothing emits it here); [mag-1] / [mag-2] spell damage uses `Blast`.
`GameMode` 0-2, `RoundPhase` 0-3, `RoundEnd` 0-4 (protocol 16: `GameMode` 3 `Siege`, `RoundEnd` 5 `Held`). No new `PlayerButton`, `EventKind`, `WorldOpKind` or
`EntityKind`; `buildHash` gets no new input. The three messages go on the events channel and are taken on
receipt, not by opSeq (they are not stream events). Sizes pinned by `FightWire.SizesAreAsDesigned`.

## Bots

`PilotSettings::fight` (`vortex_server --fight`, `vortex_bot --fight`): `net::Bot` hands its pilot the living
enemies (`RemotePlayers()` on the other roster team, dead bit clear) and whether it may cast (alive, a charge,
cooldown 0) before each tick; a dead bot sends neutral inputs. The pilot (`BotPilot::SetTargets`, `SetCanCast`)
holds the nearest enemy (x / z, ties the lower slot) until it leaves the list; runs toward it beyond
`keepDistance + 4` (16 m), backs off under `keepDistance - 4`, strafes at right angles between (direction flipped
every `strafeTicks`, the first from the seed); jumps as before; turns back at the play bounds' margin; aims its
eye at the enemy's feet (0.1 m up, `sim::AimAngles`); casts on an edge (one tick down) once it held the target
`reactionTicks` (20) and the target is within `fightRange` (30 m). No line of sight is checked (the blast carves
cover). Deterministic: no randomness besides the pilot's seed, remote players by slot. Without a target it
wanders as before.

Gate **G22** (`tools/verify.sh` tier `full`, no UDP port): `vortex_server --session=duel.session --clients 4
--fight --until-round-end --require-winner --ticks 30000 --loss 0.05 --delay-ms 40 --jitter-ms 30` exits 0 with
`Round: team N wins`, `hashes equal`, four `Entities: ... agree`, no check mismatch and `Fight: kills K` with
K >= 5.

## Practice

`Shredborne --practice [--bots N] [--mode deathmatch|felling]` (N 1-3, default 1; 0 is refused, as a round needs a player
on each team): an in-process `net::Server` on `net::LoopbackTransport`, driven on the game's main thread (transports
are main-thread only) at most 8 ticks a frame with at most 8 ticks of backlog kept (a longer hitch is dropped, never
run fast later: `Server::Advance`'s bounds), with in-process `net::Bot`s, all built by `InProcessServer` (`src/Practice.cpp`). The region is the playground of
`playground.session` written in code, the spawns of `duel.session`, `min_players = 1 + bots`, `score_limit = 10`,
`round_seconds = 480`; felling adds the towers of `felling.session`. The player is slot 0 (team 1); the bots'
seeds are `0xb07 + i`. When the round is over, Enter starts a new one. The offline sandbox (no flag; G3-G10, the
editor) is unchanged.

## HUD

The game's fight HUD (`src/FightHud.cpp`, `HudCanvas`; no ImGui), drawn only in a fight mode:

- health: a 200 x 14 px bar at the bottom centre (green above 60, yellow above 30, red below; white outline while
  protected) with the number beside it;
- charges: `maxCharges` pips of 6 x 6 px under the crosshair, the next one filling from the bottom;
- the combat feel (`src/CombatFeel.cpp` over `fx::HitMarker` and `fx::DamageVignette`, fx-budget.md "Combat feel"):
  a hit marker (a short X of dots round the crosshair, 0.22 s, with `ui.hit.confirm`) whenever the owner block's
  `hits` changes, and a larger red X (0.5 s, with `ui.hit.kill`) when its `killSeq` changes (protocol 25); a red
  screen edge in the present pass when the own health drops (a pulse per hit, larger for a larger hit, stronger
  towards the side of the newest threat within 1 s and 40 m: a goblin's swing or another player's cast), a faint
  beating edge under 35 % health, and `sfx.player.hurt` (-4 to 0 dB by the share lost). The offline game feeds the same
  code from its goblin hits;
- the kill feed at the top right under the frame rate (`KILLER > VICTIM  CAUSE`, names in team colours, 6 s, at
  most 5);
- the round banner at the top centre: `BLUE 3 : 2 RED   7:42`, `WAITING FOR PLAYERS A/B`, `STARTS IN N`,
  `OVERTIME`; a siege's second line `SANCTUM 12/30` (the hold in seconds, red and large while it runs; counted from
  the client's tick estimate and `RoundUpdate::holdSince`) and in the countdown the own role (`DEFEND THE SANCTUM IN THE
  KEEP`, `TAKE THE SANCTUM: HOLD IT 30 S`); at the end `BLUE WINS` / `RED WINS` / `DRAW` with the reason (`SANCTUM
  HELD`, a siege's time out `THE KEEP HELD OUT`), large in the middle;
- the scoreboard (Tab held, or `--scoreboard`): two columns by team, `P3   K 4   D 2`, the own row `YOU`;
- the death screen: `KILLED BY P2 (BLAST)` and `RESPAWN IN 2.4`, the crosshair and pips hidden; under it, and before
  the first spawn, the attune menu (magic.md "What a player carries");
- `Cast not run:` keeps its line (`NO CHARGE`, `DEAD`).

Team colours: team 1 blue `Rgba(70, 130, 255)`, team 2 red `Rgba(230, 70, 60)`; figures take their team's torso
colour, a dead remote figure is hidden. Names are `P<slot + 1>`, the own one `YOU`. The exit line of a session or
practice client: `Fight: slot S team T health H kills K deaths D, round <phase> A-B`.

## Stages

| Stage | What | State |
|---|---|---|
| [wp-7] | M2a first fight: health, damage, death, respawn, teams, charges, rounds, Felling, fighting bots (G22), the fight HUD, offline practice | built (engine and game [wp-7] commits, 2026-11-23); the owner's taste check open |
| siege | Hollowkeep in sessions (`RegionTemplateId::Hollowkeep`), `mode = siege`, `hollowkeep.session`, the attune menu, protocol 16 | built 2026-11-27; the castle siege with friends is the game's owner check 33 |

## Open questions

- The owner's taste check after the first playtest: too fast, too slow, too lethal?
